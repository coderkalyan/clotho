// or combines block events; the end of a task that takes time is when its
// last statement has executed.
module top;
  bit [2:0] x;
  covergroup cg @@(begin t or end t);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
    is3: coverpoint x { bins b = {3}; }
    is4: coverpoint x { bins b = {4}; }
  endgroup
  cg c = new;
  task t;
    x = 2;
    #1;
    x = 3;
  endtask
  initial begin
    x = 1;
    t();
    x = 4;
    #1;
    $display("1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
    $display("3=%0.0f 4=%0.0f", c.is3.get_inst_coverage(), c.is4.get_inst_coverage());
  end
endmodule
