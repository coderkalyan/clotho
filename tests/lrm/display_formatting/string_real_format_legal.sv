// The legal counterpart of string_real_format.
module top;
  string s = "1.5";
  initial begin
    $display("%f", s.atoreal());
  end
endmodule
