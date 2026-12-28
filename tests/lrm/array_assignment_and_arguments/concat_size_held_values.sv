// 7.6, 10.10: a concatenation with another number of elements than its fixed-size array assigns
// nothing, also where its value is held on the way: across a delay or event control, as a member
// of a pattern, or as an arm of a conditional operator.
module top;
  typedef int a2 [2];
  typedef struct { int v [2]; int k; } st;
  int q [$] = '{1, 2, 3};
  int two [$] = '{4, 5};
  int z [2] = '{5, 6};
  int a [2] = '{7, 8}, b [2] = '{7, 8}, c [2] = '{7, 8}, d [2] = '{7, 8};
  int g [2][2] = '{'{7, 8}, '{7, 8}};
  int x = 7, y = 8;
  st t = '{'{7, 8}, 9};
  logic s = 1'b1;
  event go;

  // Each execution of the statement has its own result of the comparison of sizes.
  task automatic later(int wait_for, int src [$]);
    int held [2] = '{0, 0};
    held = #(wait_for) {src};
    $display("%0d %p", wait_for, held);
  endtask

  initial begin
    a = {q};
    b = #1 {q};
    c <= #1 {q};
    d = #1 s ? {q} : z;
    d <= #1 s ? {q} : z;
    #2 $display("%p %p %p %p", a, b, c, d);
    '{x, y} = a2'({q});
    '{x, y} = #1 a2'({q});
    $display("%0d %0d", x, y);
    t = '{s ? {q} : z, 1};
    t = '{{q}, 1};
    t = #1 '{{q}, 1};
    t <= '{s ? {q} : z, 1};
    t <= #1 '{s ? {q} : z, 1};
    #2 $display("%p", t.v);
    g = '{{q}, '{1, 2}};
    g = #1 '{{q}, '{1, 2}};
    g <= #1 '{{q}, '{1, 2}};
    #2 $display("%p", g[0]);
    fork #1 -> go; join_none
    b = @go {q};
    c <= @go s ? {q} : z;
    #1 -> go;
    a = (d = {q});
    #1 $display("%p %p %p %p", a, b, c, d);

    // As many elements as the target has.
    q = two;
    b = #1 {q};
    c <= #1 {q};
    d = #1 s ? {q} : z;
    s = 0;
    a = #1 s ? {q} : z;
    #1 $display("%p %p %p %p", a, b, c, d);
    '{x, y} = #1 a2'({q});
    $display("%0d %0d", x, y);
    t = #1 '{s ? {q} : z, 1};
    g <= #1 '{{q}, '{1, 2}};
    #2 $display("%p %p", t, g);

    q = '{1, 2, 3};
    fork
      later(2, q);
      later(1, two);
    join
  end
endmodule
