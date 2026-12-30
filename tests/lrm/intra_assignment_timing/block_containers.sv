// 9.4.5: a blocking intra-assignment delay or event control evaluates the right side before it
// waits and writes the target after, for strings, containers and aggregates as for a vector.
module top;
  typedef struct {
    string s;
    int q [$];
  } rec_t;
  logic clk = 0;
  string s, t = "old", word = "abc", names [3];
  int q [$], r [$] = '{1, 2};
  int bounded [$:1];
  int d [], f [2] = '{7, 8};
  int aa [string], ab [string] = '{"k": 1};
  rec_t x, y;
  rec_t list [2];
  int idx = 0;

  always #5 clk = ~clk;

  // Each call keeps its own sample while others wait at the same statements.
  task automatic later(int wait_for, int tag);
    string mine;
    int held [$];
    mine = #(wait_for) $sformatf("t%0d", tag);
    held = #(wait_for) '{tag, tag};
    $display("task %0d %s %p %0t", tag, mine, held, $time);
  endtask

  initial begin
    y.s = "y";
    y.q = '{4};
    fork
      #1 begin
        t = "new";
        r = '{100};
        f[0] = 0;
        ab["k"] = 2;
        y.s = "changed";
        y.q.push_back(9);
      end
    join_none
    s = #2 t;
    $display("%s %s", s, t);
    t = "old";
    r = '{1, 2};
    fork #1 begin t = "new"; r = '{100}; end join_none
    q = @(posedge clk) r;
    $display("%p %p %0t", q, r, $time);
    r = '{3, 4};
    fork #1 r = '{100}; join_none
    d = #2 r;
    $display("%p %p", d, r);
    fork #1 f[1] = 0; join_none
    q = #2 f;
    $display("%p %p", q, f);
    bounded = #1 f;
    $display("%p", bounded);
    fork #1 ab["k"] = 3; join_none
    aa = #2 ab;
    $display("%p %p", aa, ab);
    y.s = "y";
    y.q = '{4};
    fork #1 y.s = "changed"; join_none
    x = #2 y;
    $display("%p %s", x, y.s);
    y.q = '{5};
    fork #1 y.q = '{6}; join_none
    list[1] = #2 y;
    $display("%p %p", list[1], y.q);
    // The target's index is evaluated after the wait, as for a vector.
    fork #1 idx = 1; join_none
    names[idx] = #2 "n";
    $display("%p", names);
    word[0] = #1 "A";
    $display("%s", word);
    fork
      later(3, 1);
      later(1, 2);
    join
    $finish;
  end
endmodule
