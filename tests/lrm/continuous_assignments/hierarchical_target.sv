// The target may be a net of another instance, named hierarchically. Only that instance's
// net is driven.
module sub;
  wire [3:0] n;
endmodule

module top;
  logic [3:0] a;
  sub u();
  sub other();
  assign u.n = a;
  initial begin
    a = 4'b0110;
    #1 $display("u.n=%b other.n=%b", u.n, other.n);
    a = 4'b1001;
    #1 $display("u.n=%b other.n=%b", u.n, other.n);
  end
endmodule
