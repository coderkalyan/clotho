// 9.4.2.1 with 6.21: each activation that waits at a list waits for the members
// of its own object and for its own automatic variables.
class Item;
  int x;
  bit b;
endclass

module top;
  Item t [2];
  Item f [3];
  Item g [2];

  task automatic watch(input Item o, input int id);
    forever @(o.x or posedge o.b) $display("task call %0d at %0d", id, $time);
  endtask

  initial begin
    foreach (t[j]) t[j] = new;
    foreach (f[j]) f[j] = new;
    foreach (g[j]) g[j] = new;

    fork
      watch(t[0], 0);
      watch(t[1], 1);
    join_none

    for (int j = 0; j < 3; j++)
      fork
        automatic int k = j;
        automatic Item o = f[j];
        forever @(o.x or posedge o.b) $display("thread %0d at %0d", k, $time);
      join_none

    for (int j = 0; j < 2; j++)
      fork
        automatic int k = j;
        automatic bit v = 0;
        forever @(v or g[k].x) $display("own variable or object %0d at %0d", k, $time);
        #(10 + k) v = 1;
      join_none

    #1 t[1].x = 1;
    #1 t[0].b = 1;
    #1 f[2].b = 1;
    #1 f[0].x = 1;
    #1 f[1].b = 1;   // t=5
    #15 g[1].x = 1;  // t=20
    #1 g[0].x = 1;
  end
endmodule
