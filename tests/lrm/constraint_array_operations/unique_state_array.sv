// The elements of a state array in a unique group exclude their current values from the random
// members (18.5.4, 18.3).
module t;
  class C;
    rand bit [1:0] x;
    bit [1:0] q[$] = '{0, 2};
    constraint u { unique {x, q}; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen;

  task run(string name);
    failed = 0;
    seen = 0;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $write("%s: failed %0d, x", name, failed);
    for (int i = 0; i < 4; i++) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    run("two elements");
    c.q.push_back(1);
    run("three elements");
  end
endmodule
