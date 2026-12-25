// Each instance of a module has its own covergroup: the variables, the clock
// and the block it names are those of that module instance.
module sub;
  bit run;
  bit [1:0] x;
  int n;
  covergroup by_clock @(run);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  covergroup by_block @@(begin blk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  by_clock c = new;
  by_block b = new;
  always @(run) begin : blk
    n = n + 1;
  end
endmodule
module top;
  sub u1();
  sub u2();
  initial begin
    u1.x = 1;
    u2.x = 2;
    #1 u1.run = 1;
    #1;
    $display("run u1, clock: u1 1=%0.0f 2=%0.0f, u2 1=%0.0f 2=%0.0f",
             u1.c.is1.get_inst_coverage(), u1.c.is2.get_inst_coverage(),
             u2.c.is1.get_inst_coverage(), u2.c.is2.get_inst_coverage());
    $display("run u1, block: u1 1=%0.0f 2=%0.0f, u2 1=%0.0f 2=%0.0f",
             u1.b.is1.get_inst_coverage(), u1.b.is2.get_inst_coverage(),
             u2.b.is1.get_inst_coverage(), u2.b.is2.get_inst_coverage());
    u1.x = 2;
    #1 u2.run = 1;
    #1;
    $display("run u2, clock: u1 1=%0.0f 2=%0.0f, u2 1=%0.0f 2=%0.0f",
             u1.c.is1.get_inst_coverage(), u1.c.is2.get_inst_coverage(),
             u2.c.is1.get_inst_coverage(), u2.c.is2.get_inst_coverage());
    $display("run u2, block: u1 1=%0.0f 2=%0.0f, u2 1=%0.0f 2=%0.0f",
             u1.b.is1.get_inst_coverage(), u1.b.is2.get_inst_coverage(),
             u2.b.is1.get_inst_coverage(), u2.b.is2.get_inst_coverage());
  end
endmodule
