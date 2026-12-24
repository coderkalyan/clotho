// A coverpoint may read through a virtual interface; which interface that is
// is decided when the covergroup is sampled.
interface bus_if;
  bit [3:0] data;
endinterface

module test;
  bus_if i0 ();
  bus_if i1 ();
  virtual bus_if vif;
  int cov, tot;

  covergroup cg;
    cp: coverpoint vif.data {
      bins one = {1};
      bins two = {2};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    i0.data = 1;
    i1.data = 2;
    vif = i0;
    c = new;
    c.sample(); show("i0");
    vif = i1;
    c.sample(); show("i1");
  end
endmodule
