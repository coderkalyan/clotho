// Members divided at different places still connect bit for bit.
module top;
  wire [3:0] a, b, c;
  wire [5:0] d, e;
  assign d = 6'b110100;
  assign e = 6'b100111;
  alias {a, b, c} = {d, e};

  initial begin
    #1 $display("a=%b b=%b c=%b", a, b, c);
    $finish;
  end
endmodule
