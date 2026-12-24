// 23.6, 13.4.2: a.count.n and b.count.n are two variables: each instance of a
// module has its own static items.
module sub;
  function int count();
    int n;
    n++;
    return n;
  endfunction
endmodule

module top;
  sub a();
  sub b();

  initial begin
    $display("%0d", a.count());
    $display("%0d", a.count());
    $display("%0d", b.count());
  end
endmodule
