// An unpacked structure needs a format specification.
module top;
  struct {logic [7:0] a;} s = '{8'h15};
  initial begin
    $display(s);
  end
endmodule
