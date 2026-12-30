// 11.4.14.4, 13.5.2: a range reads a `ref` argument that is an element of an array which was unpacked before it. If two
// operands have written the element, it has the value of the last one.
module top;
  typedef struct { byte n, m; } pair_t;
  byte fixed [5:0], q [$], a [$];
  pair_t pairs [$];
  function automatic void show(string name);
    $display("%s: %0d", name, a.size());
    a = {};
  endfunction
  task automatic fixed_array(ref byte r, input string name);
    {>>{fixed, a with [0 +: r]}} = 96'h01_02_03_04_05_06_A1_A2_A3_A4_A5_A6;
    show(name);
  endtask
  task automatic range_of_array(ref byte r, input string name);
    {>>{fixed with [4:2], a with [0 +: r]}} = 72'h01_02_03_A1_A2_A3_A4_A5_A6;
    show(name);
  endtask
  task automatic queue(ref byte r, input string name);
    {>>{q with [0:2], a with [0 +: r]}} = 72'h01_02_03_A1_A2_A3_A4_A5_A6;
    show(name);
  endtask
  task automatic member(ref byte r, input string name);
    {>>{pairs with [0:1], a with [0 +: r]}} = 80'h01_05_02_06_A1_A2_A3_A4_A5_A6;
    show(name);
  endtask
  task automatic twice(ref byte r);
    {>>{q with [0:2], r, a with [0 +: r]}} = 72'h01_01_01_04_A1_A2_A3_A4_A5;
    show("last of two");
  endtask
  initial begin
    fixed_array(fixed[5], "first");
    fixed_array(fixed[0], "last");
    range_of_array(fixed[2], "in the range");
    fixed[5] = 6;
    range_of_array(fixed[5], "before the range");
    // The elements of a queue that has been pushed to and popped from do not start at the beginning of its memory.
    repeat (5) q.push_back(6);
    repeat (3) begin
      void'(q.pop_front());
      q.push_back(6);
    end
    queue(q[0], "queue");
    queue(q[2], "end of the range");
    queue(q[4], "after the range");
    twice(q[1]);
    pairs = '{'{0, 0}, '{0, 0}};
    member(pairs[1].n, "member");
  end
endmodule
