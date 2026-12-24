// 13.5, 10.7, 11.4.12: an output is assigned to a concatenation as the right side of an
// assignment is: extra bits are dropped, and the sign of the formal decides how it is extended.
module t;
  logic [3:0] a, b;
  logic [7:0] c;
  logic [5:0] d;
  task narrow(output byte o); o = -2; endtask
  task wide(output int o); o = 32'hffff_f2ab; endtask
  initial begin
    narrow({a, b, c});
    $display("%h %h %h", a, b, c);
    wide({a, d});
    $display("%b %b", a, d);
  end
endmodule
