// An input argument that is a virtual interface keeps the interface instance
// passed to new; the coverpoint reads it at the sample.
interface ifc;
  bit [1:0] x;
endinterface
module top;
  ifc i1();
  ifc i2();
  ifc i3();
  covergroup cg (virtual ifc f);
    is1: coverpoint f.x { bins b = {1}; }
    is2: coverpoint f.x { bins b = {2}; }
    is3: coverpoint f.x { bins b = {3}; }
  endgroup
  virtual ifc v;
  cg a, b;
  initial begin
    v = i1;
    a = new(v);
    v = i2;
    b = new(v);
    v = i3;
    i1.x = 1;
    i2.x = 2;
    i3.x = 3;
    a.sample();
    b.sample();
    $display("a: 1=%0.0f 2=%0.0f 3=%0.0f", a.is1.get_inst_coverage(), a.is2.get_inst_coverage(),
             a.is3.get_inst_coverage());
    $display("b: 1=%0.0f 2=%0.0f 3=%0.0f", b.is1.get_inst_coverage(), b.is2.get_inst_coverage(),
             b.is3.get_inst_coverage());
  end
endmodule
