// 18.13.2: $urandom_range has two arguments.
module top;
  int unsigned v;
  initial begin
    v = $urandom_range(7, 0, 1);
    $display("in range: %b", v <= 7);
  end
endmodule
