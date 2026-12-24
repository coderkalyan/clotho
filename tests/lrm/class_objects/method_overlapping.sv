// 8.6, 8.11: overlapping calls of one task keep their own object, arguments
// and variables across a delay.
class Worker;
  int id;
  function new(int id);
    this.id = id;
  endfunction
  task run(int d);
    int start;
    start = d * 10;
    #d;
    $display("at %0d: id %0d, start %0d", $time, id, start);
  endtask
endclass

module top;
  Worker a, b;
  initial begin
    a = new(1);
    b = new(2);
    fork
      a.run(2);
      b.run(1);
      a.run(3);
    join
  end
endmodule
