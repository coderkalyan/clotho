// $size(d) is state and does not constrain the size of d. The queue keeps the size
// that the program gave it, and x is below that size.
module top;
  class C;
    rand bit [7:0] d[$:7];
    rand bit [2:0] x;
    constraint c { x < $size(d); }
  endclass

  C c;
  bit [7:0] seen;
  int fails, resized;

  task run(int size);
    fails = 0;
    resized = 0;
    seen = 0;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.d.size() != size) resized++;
      seen[c.x] = 1;
    end
    $display("size=%0d fails=%0d resized=%0d x=%b", size, fails, resized, seen);
  endtask

  initial begin
    c = new;
    c.d = {1, 2, 3};
    run(3);
    c.d = {1, 2, 3, 4, 5};
    run(5);
  end
endmodule
