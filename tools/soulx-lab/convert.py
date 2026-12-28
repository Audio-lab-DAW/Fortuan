# SoulX-Singer checkpoint -> one GGUF file for soulx.cpp.  python convert.py model-mf.pt out.gguf f16|q8_0|f32
import sys,torch,numpy as np,gguf
src,out,ty=sys.argv[1:4]
Q={'f32':gguf.GGMLQuantizationType.F32,'f16':gguf.GGMLQuantizationType.F16,'q8_0':gguf.GGMLQuantizationType.Q8_0,'q4_0':gguf.GGMLQuantizationType.Q4_0}[ty]
sd=torch.load(src,map_location='cpu',weights_only=True,mmap=True)['state_dict']
w=gguf.GGUFWriter(out,'soulx'); w.add_bool('soulx.meanflow','cfm_decoder.model.diff_estimator.interval.weight' in sd); w.add_file_type(int(Q))
R=[('cfm_decoder.model.diff_estimator.layers.','d.'),('cfm_decoder.model.diff_estimator.','d.'),('cfm_decoder.model.cond_emb','cond_emb'),('vocoder.model.backbone.convnext.','v.'),('vocoder.model.backbone.','v.'),('vocoder.model.head.','v.'),('self_attn.',''),('mlp.gate_proj','gate'),('mlp.up_proj','up'),('mlp.down_proj','down'),('input_layernorm.to_weight','n1'),('post_attention_layernorm.to_weight','n2'),('norm.to_weight','norm')]
n=0
for k,v in sd.items():
    if 'istft' in k or 'hann' in k: continue
    a=v.float().numpy(); s=k
    for x,y in R: s=s.replace(x,y)
    if 'dwconv.weight' in k: a=a[:,0,:].T.copy(); q=gguf.GGMLQuantizationType.F32          # [7,C]: one row for each tap
    elif 'embed.weight' in k: a=a.transpose(0,2,1).reshape(a.shape[0],-1).copy(); q=Q      # [1024, 7*128]: taps side by side
    elif 'grn' in k: a=a.reshape(-1).copy(); q=gguf.GGMLQuantizationType.F32
    elif a.ndim==2 and 'mel_basis' not in k and 'encoder' not in k: q=Q
    else: q=gguf.GGMLQuantizationType.F32
    w.add_tensor(s,gguf.quants.quantize(a,q),raw_dtype=q); n+=a.size
w.write_header_to_file(); w.write_kv_data_to_file(); w.write_tensors_to_file(); w.close(); print(out,n/1e6,'M numbers')
