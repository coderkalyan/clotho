// 7.10.3: a reference to a string element or to a whole inner queue follows the
// element to its new index, like one to an int.
module top;
  string sq[$] = {"a", "b"};
  int nq[$][$] = '{ '{1, 2}, '{3} };

  function automatic void change_string(ref string r);
    sq.push_front("front");
    r = "changed";
  endfunction

  function automatic void change_queue(ref int r[$]);
    nq.push_front({7});
    r.push_back(9);
  endfunction

  initial begin
    change_string(sq[0]);
    $display("string %0d: %s %s %s", sq.size(), sq[0], sq[1], sq[2]);
    change_queue(nq[0]);
    $display("queue %0d: sizes %0d %0d %0d, last %0d", nq.size(), nq[0].size(), nq[1].size(),
             nq[2].size(), nq[1][2]);
  end
endmodule
