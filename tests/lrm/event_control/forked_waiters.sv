// 9.4.2 with 4.3, 6.21 and 9.3.2: every process that waits for an event resumes
// at it. Processes forked from one statement each wait for their own operands,
// also when the task that forked them has returned.
class Item;
  int v;
endclass

module top;
  logic clk = 0;
  logic [7:0] woke = '0;
  int changed [3], rose [3], member [3], equal [3], returned [3];
  Item objs [3];

  task automatic spawn(input int id);
    bit v = 0;
    fork
      @(v) returned[id] = $time;
      #(5 + id) v = 1;
    join_none
  endtask

  initial begin
    foreach (objs[j]) objs[j] = new;

    for (int j = 0; j < 8; j++)
      fork
        automatic int k = j;
        @(posedge clk) woke[k] = 1;
      join_none

    for (int j = 0; j < 3; j++) spawn(j);

    for (int j = 0; j < 3; j++)
      fork
        automatic int k = j;
        automatic bit v = 0;
        @(v) changed[k] = $time;
        @(posedge v) rose[k] = $time;
        #(10 + k) v = 1;
      join_none

    for (int j = 0; j < 3; j++)
      fork
        automatic int k = j;
        @(objs[k].v) member[k] = $time;
        @(objs[k].v == 1) equal[k] = $time;
      join_none

    #1 clk = 1;
    #20 objs[2].v = 2;  // t=21
    #1 objs[0].v = 2;
    #1 objs[1].v = 2;
    #1 objs[1].v = 1;   // t=24
    #1 objs[2].v = 1;
    #1 objs[0].v = 1;
    #1 $display("one edge: %b", woke);
    $display("task has returned: %0d %0d %0d", returned[0], returned[1], returned[2]);
    $display("own variable, change: %0d %0d %0d", changed[0], changed[1], changed[2]);
    $display("own variable, posedge: %0d %0d %0d", rose[0], rose[1], rose[2]);
    $display("own object, member: %0d %0d %0d", member[0], member[1], member[2]);
    $display("own object, comparison: %0d %0d %0d", equal[0], equal[1], equal[2]);
  end
endmodule
