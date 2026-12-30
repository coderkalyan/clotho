// Only the loop of the arm that is taken applies. With a null h, the first
// condition is ERROR && FALSE and the second is ERROR || TRUE.
module top;
  class Item;
    int v;
    function new(int v);
      this.v = v;
    endfunction
  endclass

  class C;
    rand bit [2:0] x;
    Item h;
    int q1[$] = {0, 1};
    int q2[$] = {3, 4};
    int q3[$] = {6, 7};
    constraint c {
      if (h.v == 1 && h != null) foreach (q1[i]) x != q1[i];
      else if (h.v == 2 || h == null) foreach (q2[i]) x != q2[i];
      else foreach (q3[i]) x != q3[i];
    }
  endclass

  C c;

  task run(string name);
    bit [7:0] seen;
    int fails;
    seen = 0;
    fails = 0;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("%s fails=%0d seen=%b", name, fails, seen);
  endtask

  initial begin
    c = new;
    run("null");
    c.h = new(1);
    run("first");
    c.h = new(2);
    run("second");
    c.h = new(3);
    run("third");
  end
endmodule
