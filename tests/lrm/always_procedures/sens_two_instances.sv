// 9.2.2.2.1, 11.5.3: the longest static prefix depends on the parameters of the
// instance, so each instance has its own list.
module sub #(parameter int P = 0) ();
  int m [4];
  int y;

  function int get();
    return m[P];
  endfunction

  always_comb begin
    y = get();
    if ($time > 0) $display("P=%0d run at %0d", P, $time);
  end
endmodule

module top;
  sub #(1) u1();
  sub #(2) u2();

  initial begin
    #1 u1.m[2] = 5;
    #1 u2.m[2] = 5;
    #1 u1.m[1] = 5;
  end
endmodule
