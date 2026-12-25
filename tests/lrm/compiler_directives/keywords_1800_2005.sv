// "1800-2005" reserves the words of Table 22-4, such as int and logic, but not the
// 23 words that 1800-2009 added, Table 22-5 (22.14.6).
`begin_keywords "1800-2005"
module t;
  int accept_on = 1, checker = 1, endchecker = 1, eventually = 1, global = 1,
      implies = 1, let = 1, nexttime = 1, reject_on = 1, restrict = 1,
      s_always = 1, s_eventually = 1, s_nexttime = 1, s_until = 1,
      s_until_with = 1, strong = 1, sync_accept_on = 1, sync_reject_on = 1,
      unique0 = 1, until = 1, until_with = 1, untyped = 1, weak = 1;
  logic [3:0] v = 5;
  initial begin
    $display("%0d", accept_on + checker + endchecker + eventually + global
        + implies + let + nexttime + reject_on + restrict + s_always
        + s_eventually + s_nexttime + s_until + s_until_with + strong
        + sync_accept_on + sync_reject_on + unique0 + until + until_with
        + untyped + weak);
    $display("%0d", v);
  end
endmodule
`end_keywords
