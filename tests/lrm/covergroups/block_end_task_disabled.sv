// The end event does not occur for a task that another process disables while
// it waits.
module top;
  bit [1:0] x;
  covergroup cg @@(end t);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  cg c = new;
  task t;
    x = 1;
    #10;
    x = 2;
  endtask
  initial begin
    fork
      t();
      #5 disable t;
    join
    $display("disabled: 1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
    t();
    $display("finished: 1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
  end
endmodule
