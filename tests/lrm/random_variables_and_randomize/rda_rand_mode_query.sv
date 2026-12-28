// 18.8: the form of rand_mode() that returns the mode accepts only singular
// variables, so it is illegal on an unpacked array without an index.
module top;
  class C;
    rand int d[];
  endclass

  C p = new;
  int mode;

  initial begin
    p.d = new[4];
    p.d.rand_mode(0);
    mode = p.d.rand_mode();
    $display("mode=%0d", mode);
  end
endmodule
