// 8.29: an object lives as long as a process has a handle to it, as an argument
// or as this, after the variable that named it is null. The garbage invites the
// simulator to reclaim memory meanwhile; no amount guarantees that it does.
class Junk;
  int data[1024];
endclass

class Job;
  int id;
  function new(int id);
    this.id = id;
  endfunction
  task run();
    #20;
    $display("own method %0d", id);
  endtask
endclass

module top;
  Job obj;

  task automatic watch(Job j, int d);
    #d;
    $display("argument %0d", j.id);
  endtask

  task automatic make_garbage();
    Junk junk;
    repeat (10) begin
      #1;
      repeat (1000) junk = new;
    end
  endtask

  initial begin
    obj = new(7);
    fork
      watch(obj, 20);
      watch(obj, 21);
    join_none
    #1;
    obj = null;
    make_garbage();
    obj = new(8);
    fork
      obj.run();
    join_none
    #1;
    obj = null;
    make_garbage();
  end
endmodule
