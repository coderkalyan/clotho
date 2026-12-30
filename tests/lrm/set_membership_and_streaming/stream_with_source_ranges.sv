// Ruling on 11.4.14.4: a range against the direction of its array selects nothing, and one past the end of a queue or
// dynamic array gives default values for the elements that are not there. Constant bounds change nothing.
module top;
  byte q [$] = '{1, 2, 3, 4, 5};
  byte d [] = '{1, 2, 3, 4, 5};
  byte f [0:4] = '{1, 2, 3, 4, 5};
  byte g [4:0] = '{1, 2, 3, 4, 5};
  byte v [$];
  int i = 3, n = 0;
  function void show(string name);
    $write("%s %0d:", name, v.size());
    foreach (v[k]) $write(" %0d", v[k]);
    $write("\n");
  endfunction
  initial begin
    v = {>>{q with [3:1]}}; show("queue");
    v = {>>{q with [i:1]}}; show("queue");
    v = {>>{d with [3:1]}}; show("dynamic");
    v = {>>{f with [i:1]}}; show("fixed");
    v = {>>{g with [3:1]}}; show("descending");
    v = {>>{g with [1:i]}}; show("descending");
    v = {>>{d with [0:n-1]}}; show("dynamic");
    v = {>>{q with [3:9]}}; show("queue");
    v = {>>{d with [i+4 +: 3]}}; show("dynamic");
    if (n > 0) v = {>>{q with [-1:1]}};
    if (n > 0) {>>{q with [-1 +: 2]}} = 16'h0102;
    {>>{q with [3:1]}} = 8'h09;
    $display("%0d %0d", q.size(), q[3]);
  end
endmodule
