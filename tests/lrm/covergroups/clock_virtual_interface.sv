// A clocking event can go through a virtual interface. An input argument keeps
// the interface passed to new; a ref argument or a property follows a later
// assignment. x is 1 when i1 is clocked and 2 when i2 is.
interface ifc;
  bit clk;
endinterface
module top;
  ifc i1();
  ifc i2();
  bit [1:0] x;
  covergroup by_input (virtual ifc f) @(posedge f.clk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  covergroup by_ref (ref virtual ifc f) @(posedge f.clk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  class C;
    virtual ifc vif;
    covergroup cg @(posedge vif.clk);
      is1: coverpoint x { bins b = {1}; }
      is2: coverpoint x { bins b = {2}; }
    endgroup
    function new(virtual ifc f);
      vif = f;
      cg = new;
    endfunction
  endclass
  virtual ifc v;
  by_input ci;
  by_ref cr;
  C o;
  initial begin
    v = i1;
    ci = new(v);
    cr = new(v);
    o = new(v);
    #1;
    v = i2;
    o.vif = i2;
    #1;
    x = 1;
    i1.clk = 1;
    #1;
    x = 2;
    i2.clk = 1;
    #1;
    $display("input: i1=%0.0f i2=%0.0f", ci.is1.get_inst_coverage(), ci.is2.get_inst_coverage());
    $display("ref: i1=%0.0f i2=%0.0f", cr.is1.get_inst_coverage(), cr.is2.get_inst_coverage());
    $display("property: i1=%0.0f i2=%0.0f", o.cg.is1.get_inst_coverage(), o.cg.is2.get_inst_coverage());
  end
endmodule
