// 16.3: a jump in a fail statement acts on the loop or function around the assertion.
module top;
  function automatic int visit(int limit);
    for (int i = 0; i < 10; i++) begin
      assert (i != 3) else continue;
      assert (i < limit) else break;
      $display("visit %0d", i);
    end
    assert (limit > 2) else return -1;
    return limit;
  endfunction
  int r;
  initial begin
    r = visit(5);
    $display("returned %0d", r);
    r = visit(2);
    $display("returned %0d", r);
  end
endmodule
