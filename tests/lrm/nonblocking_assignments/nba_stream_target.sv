// A.8.5 footnote 52, 11.4.14.3: a streaming concatenation is a legal nonblocking
// target and unpacks when the update is performed.
module top;
  logic [3:0] a, b;

  initial begin
    a = 4'h0;
    b = 4'h0;
    {<< 4 {a, b}} <= 8'h12;
    $display("before a=%h b=%h", a, b);
    #1 $display("after a=%h b=%h", a, b);
  end
endmodule
