import unittest
from datetime import datetime, timezone

import nothing_waits as n

NOW = datetime(2027, 1, 2, 12, tzinfo=timezone.utc)


class Waits(unittest.TestCase):
    def test_one_system_built_and_not_out(self):
        jobs = [('mac', 2006, '2027-01-02T09:00:00Z', 'main'), ('win', 1899, '2027-01-02T09:00:00Z', 'main'),
                ('linux', 2007, '2027-01-02T11:45:00Z', 'main')]
        got = n.unpublished(jobs, {'mac': 1899, 'win': 1899, 'linux': 1899}, NOW)
        self.assertEqual(len(got), 1)
        self.assertIn('mac: build 2006', got[0])

    def test_system_left_out_of_the_newest_release(self):
        got = n.behind({'mac': 2007, 'win': 1899, 'linux': 2007}, 2007)
        self.assertEqual(len(got), 1)
        self.assertIn('win: people get build 1899', got[0])

    def test_idle_work_counts_drafts(self):
        pulls = [{'number': 1, 'draft': False, 'updated_at': '2027-01-02T08:00:00Z'},
                 {'number': 2, 'draft': True, 'updated_at': '2027-01-01T08:00:00Z'},
                 {'number': 3, 'draft': True, 'updated_at': '2027-01-02T08:00:00Z'}]
        got = n.idle(pulls, NOW)
        self.assertEqual([l.split(': ')[1] for l in got], ['#1', '#2'])


if __name__ == '__main__':
    unittest.main()
