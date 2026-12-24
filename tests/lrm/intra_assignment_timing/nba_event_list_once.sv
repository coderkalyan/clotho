// Either event of a list makes the update; a later event of the list does not repeat it.
module t;
  typedef struct { int x, y; } S;
  bit a = 0;
  event e, e1, e2;
  int i = 0;
  logic [3:0] p = 4'h0, q = 4'h0;
  S v = '{4, 5}, w = '{7, 8};
  S s = '{0, 0}, m = '{0, 0}, r = '{0, 0};
  task show(string tag);
    $display("%s int=%0d", tag, i);
    $display("%s concat=%h %h", tag, p, q);
    $display("%s struct=%0d %0d", tag, s.x, s.y);
    $display("%s member=%0d %0d", tag, m.x, m.y);
  endtask
  task clear();
    i = 0;
    p = 4'h0;
    q = 4'h0;
    s = '{0, 0};
    m.y = 0;
  endtask
  initial begin
    i <= @(posedge a or e) 1;
    {p, q} <= @(posedge a or e) 8'h23;
    s <= @(posedge a or e) v;
    m.y <= @(posedge a or e) 6;
    r <= repeat (2) @(e1 or e2) v;
    #1 a = 1;
    #1 show("a");
    clear();
    -> e;
    #1 show("later e");

    a = 0;
    i <= @(posedge a or e) 2;
    {p, q} <= @(posedge a or e) 8'h45;
    s <= @(posedge a or e) w;
    m.y <= @(posedge a or e) 9;
    #1 -> e;
    #1 show("e");
    clear();
    a = 1;
    #1 show("later a");

    -> e1;
    #1 $display("e1 repeat=%0d %0d", r.x, r.y);
    -> e2;
    #1 $display("e2 repeat=%0d %0d", r.x, r.y);
    r = '{0, 0};
    -> e1;
    #1 -> e2;
    #1 $display("again repeat=%0d %0d", r.x, r.y);
  end
endmodule
