// 13.4.1, 13.4.2: the implicit variable of a static function keeps strings,
// structures and queues too, and the caller gets a copy: neither a later call nor
// a change made by the caller reaches the other.
module top;
  typedef struct { int a; int b; } pair_t;
  typedef struct { int a; string s; } mixed_t;
  typedef int queue_t [$];

  pair_t t1, t2;
  queue_t q1, q2;
  mixed_t r1, r2, r3;

  function string concat(string t);
    concat = {concat, t};
  endfunction

  function pair_t sum(int x);
    sum.a = sum.a + x;
    sum.b = x;
  endfunction

  function queue_t append(int x);
    append.push_back(x);
  endfunction

  function mixed_t both(string t);
    both.a = both.a + 1;
    both.s = {both.s, t};
  endfunction

  initial begin
    $display("string %s", concat("ab"));
    $display("string %s", concat("cd"));

    t1 = sum(3);
    t2 = sum(4);
    $display("struct first %0d %0d", t1.a, t1.b);
    $display("struct second %0d %0d", t2.a, t2.b);

    q1 = append(1);
    q2 = append(2);
    $display("queue first size %0d [0]=%0d", q1.size(), q1[0]);
    $display("queue second size %0d [1]=%0d", q2.size(), q2[1]);

    r1 = both("x");
    r2 = both("y");
    r1.s = "zz";
    r3 = both("w");
    $display("struct with string first %0d %s", r1.a, r1.s);
    $display("struct with string second %0d %s", r2.a, r2.s);
    $display("struct with string third %0d %s", r3.a, r3.s);
  end
endmodule
