module top;
  typedef bit [7:0] bytes_t [3:0];
  typedef bit [31:0] word_t;
  bytes_t a;
  word_t w;
  initial begin
    w = 32'h11223344;
    a = bytes_t'(w);
    $display("a[3]=%h a[2]=%h a[1]=%h a[0]=%h", a[3], a[2], a[1], a[0]);
    a[3] = 8'h55;
    w = word_t'(a);
    $display("w=%h", w);
    $finish;
  end
endmodule
