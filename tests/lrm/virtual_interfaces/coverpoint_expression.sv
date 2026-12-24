// A coverpoint can sample through a handle, evaluated at each sample.
interface bus;
  logic [3:0] d = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  covergroup cg;
    coverpoint v.d {
      bins one = {1};
      bins two = {2};
    }
  endgroup

  cg c;

  initial begin
    a.d = 1;
    b.d = 2;
    c = new;
    v = a;
    c.sample();
    $display("%0.0f", c.get_coverage());
    v = b;
    c.sample();
    $display("%0.0f", c.get_coverage());
  end
endmodule
