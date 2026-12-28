// 9.4.5, 7.6: a blocking assignment of a container, with or without a delay or event control,
// leaves its source as it was. The queue it builds for the right side can name the target.
module top;
  int q [$], r [$], s [$] = '{1, 2, 3}, nested [$][$] = '{'{4}, '{5}};
  int d [], e [] = '{6, 7};
  int aa [string], ab [string] = '{"k": 1};
  int bounded [$:1];
  int o [2][$];
  int seen;
  event go;

  always @(q.size()) seen = q.size();

  // Each call samples before it waits, so the two keep their own values.
  task automatic run(int k);
    int mine [$];
    mine = '{k, k};
    o[k] = #(10 + k) mine;
    $display("%p %p", o[k], mine);
  endtask

  initial begin
    q = #1 s;
    #1 $display("%p %p %0d", q, s, seen);
    fork #1 -> go; join_none
    r = @go s;
    $display("%p %p", r, s);
    d = #1 e;
    $display("%p %p", d, e);
    aa = #1 ab;
    $display("%p %p", aa, ab);
    bounded = #1 s;
    $display("%p %p", bounded, s);
    q = {q, 4};
    #1 $display("%p %0d", q, seen);
    q = {q[1:$], q};
    $display("%p", q);
    q = nested[1];
    $display("%p %p", q, nested);
    q = nested.pop_front();
    $display("%p %p", q, nested);
    d = {e, 8};
    $display("%p %p", d, e);
    d = s;
    $display("%p %p", d, s);
    d = s[0:1];
    $display("%p %p", d, s);
    bounded = {s, 9};
    $display("%p %p", bounded, s);
    fork
      run(0);
      run(1);
    join
    $finish;
  end
endmodule
