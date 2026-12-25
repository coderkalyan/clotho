// 7.10.3: a reference to an element of an inner queue stays valid when methods move
// that inner queue within the outer one.
module top;
  typedef int row_t[$];
  row_t nq[$] = '{ '{1, 2}, '{3} };

  function automatic void change(ref int r);
    row_t row;
    row = {7, 8};
    nq.push_front(row);
    for (int i = 0; i < 100; i++) nq.push_back(row);
    $display("holds %0d", r);
    r = 99;
    $display("%0d: %0d %0d", nq.size(), nq[0][1], nq[1][1]);
  endfunction

  initial change(nq[0][1]);
endmodule
