// A state operand with a call in its index counts once where the list writes it twice in the same
// way. With another function or other arguments it is another member (docs/lrm/990.md).
module t;
  class C;
    rand bit [1:0] x;
    bit [1:0] s[4] = '{0, 1, 2, 3};
    bit q[$] = '{0, 0};
    bit p[$] = '{0, 0, 0};
    int v = 4;
    constraint same      { unique { x, s[q.size() - 1], s[q.size() - 1] }; }
    constraint arguments { unique { x, s[q.size() - 1], s[p.size() - 1] }; }
    constraint functions { unique { x, s[$countones(v)], s[$clog2(v)] }; }
  endclass

  C c = new;

  task automatic draw(string name);
    bit seen[4] = '{default: 0};
    int failed = 0;
    repeat (200) begin
      if (c.randomize() != 1) failed++;
      else seen[c.x] = 1;
    end
    $display("%s: failed %0d, x %b%b%b%b", name, failed, seen[0], seen[1], seen[2], seen[3]);
  endtask

  initial begin
    c.arguments.constraint_mode(0);
    c.functions.constraint_mode(0);
    draw("same");
    c.same.constraint_mode(0);
    c.arguments.constraint_mode(1);
    draw("arguments");
    c.arguments.constraint_mode(0);
    c.functions.constraint_mode(1);
    draw("functions");
  end
endmodule
