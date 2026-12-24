// 14.14 b): a global clocking in a sibling instance is not found, and a lookup
// that reaches the top without finding one is an error.
module a;
  bit c;
  global clocking @(posedge c); endclocking
endmodule

module b;
  initial begin
    @($global_clock);
    $display("tick");
  end
endmodule

module t;
  a u1();
  b u2();
endmodule
