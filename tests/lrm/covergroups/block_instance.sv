// A block event names a task of one module instance, not of all of them.
module sub;
  task t;
    top.x = 0;
  endtask
endmodule
module top;
  bit [1:0] x;
  sub u1();
  sub u2();
  covergroup cg @@(begin u1.t);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  cg c = new;
  initial begin
    x = 2;
    u2.t();
    x = 1;
    u1.t();
    $display("u1.t: %0.0f", c.is1.get_inst_coverage());
    $display("u2.t: %0.0f", c.is2.get_inst_coverage());
  end
endmodule
