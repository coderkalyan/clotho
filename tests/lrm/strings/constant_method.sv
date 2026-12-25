// A method called on a string parameter is a constant expression.
module t;
  localparam string P = "abcd";
  localparam int N = P.len();
  bit [N-1:0] v;
  initial begin
    v = '1;
    $display("%b", v);
  end
endmodule
