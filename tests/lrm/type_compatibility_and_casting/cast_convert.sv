// A cast to a type gives the value a variable of the type would hold: rounded and signed.
module top;
  typedef bit [31:0] word_t;
  int seven = 7;
  initial begin
    $display("product %0d", int'(2.0 * 3.0));
    $display("round %0d %0d %0d", int'(2.4), int'(2.5), int'(-2.5));
    $display("vector %0d", word_t'(2.5));
    $display("signed %0d", shortint'({8'hFA, 8'hCE}));
    $display("real %0.1f", real'(seven) / 2);
  end
endmodule
