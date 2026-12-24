// 10.9.2: default:'1 sets all bits of each member, and a member key overrides it.
module top;
  struct { logic [7:0] a; bit b; bit signed [31:0] c; string s; } v;
  initial begin
    v = '{default:'1, s:"hi"};
    $display("a=%h b=%b c=%h s=%s", v.a, v.b, v.c, v.s);
  end
endmodule
