// Each call uses the size and the elements that the queue has at that time.
module top;
  class C;
    rand bit [2:0] x;
    int q[$] = {1, 2};
    constraint c { foreach (q[i]) x != q[i]; }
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
    run("initial");
    c.q.push_back(5);
    run("longer");
    c.q[0] = 7;
    run("new value");
    c.q.delete();
    run("empty");
  end
endmodule
