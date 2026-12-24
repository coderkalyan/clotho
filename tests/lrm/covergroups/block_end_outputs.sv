// The end event comes immediately after a task's last statement: before the
// return passes the output's value to the actual.
module top;
  bit [1:0] x;
  covergroup cg @@(end t);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  cg c = new;
  task t(output bit [1:0] o);
    o = 2;
  endtask
  initial begin
    x = 1;
    t(x);
    $display("x=%0d: 1=%0.0f 2=%0.0f", x, c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
  end
endmodule
