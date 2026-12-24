// A const variable of a module is not a constant expression, and only those of
// the enclosing class are allowed in bins besides.
module test;
  bit [3:0] a;
  const int lim = 3;

  covergroup cg;
    cp: coverpoint a {
      bins b = {[0:lim]};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
