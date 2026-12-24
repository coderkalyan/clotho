// A covergroup in an interface covers, and is clocked by, the variables of
// the interface instance it belongs to.
interface ifc;
  bit clk;
  bit [1:0] x;
  covergroup cg @(posedge clk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  cg c = new;
endinterface
module top;
  ifc i1();
  ifc i2();
  initial begin
    i1.x = 1;
    i2.x = 2;
    #1 i2.clk = 1;
    #1;
    $display("clock i2: i1 1=%0.0f 2=%0.0f, i2 1=%0.0f 2=%0.0f",
             i1.c.is1.get_inst_coverage(), i1.c.is2.get_inst_coverage(),
             i2.c.is1.get_inst_coverage(), i2.c.is2.get_inst_coverage());
    i2.x = 1;
    #1 i1.clk = 1;
    #1;
    $display("clock i1: i1 1=%0.0f 2=%0.0f, i2 1=%0.0f 2=%0.0f",
             i1.c.is1.get_inst_coverage(), i1.c.is2.get_inst_coverage(),
             i2.c.is1.get_inst_coverage(), i2.c.is2.get_inst_coverage());
  end
endmodule
