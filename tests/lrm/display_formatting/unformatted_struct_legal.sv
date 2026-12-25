// The legal counterpart of unformatted_struct: a member is integral.
module top;
  struct {logic [7:0] a;} s = '{8'h15};
  initial begin
    $display(s.a);
  end
endmodule
