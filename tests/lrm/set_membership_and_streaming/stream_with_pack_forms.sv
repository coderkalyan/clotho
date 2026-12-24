// 11.4.14.4: in a pack, each form of with selects what the same array slice would.
module top;
  byte a [0:5] = '{8'h10, 8'h11, 8'h12, 8'h13, 8'h14, 8'h15};
  byte down [3:0];
  int n = 3;
  byte q [$];
  task automatic show(string name, byte v [$]);
    $write("%s", name);
    foreach (v[i]) $write(" %h", v[i]);
    $write("\n");
  endtask
  initial begin
    q = {>>{a with [2]}};
    show("[2]", q);
    q = {>>{a with [1:n]}};
    show("[1:n]", q);
    q = {>>{a with [1 +: 2]}};
    show("[1 +: 2]", q);
    q = {>>{a with [4 -: 2]}};
    show("[4 -: 2]", q);
    down[3] = 8'h33;
    down[2] = 8'h32;
    down[1] = 8'h31;
    down[0] = 8'h30;
    q = {>>{down with [1 +: 2]}};
    show("down [1 +: 2]", q);
  end
endmodule
