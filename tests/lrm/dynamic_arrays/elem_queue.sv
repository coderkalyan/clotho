// 7.5, 7.5.1: queue elements start empty, are separate, survive a resize, and are copied
// when they initialize another array.
module test;
  int d[][$];
  int e[][$];
  initial begin
    d = new[2];
    $display("new %0d", d[0].size());
    d[0].push_back(4);
    d[1].push_back(5);
    d[1].push_back(6);
    d = new[3](d);
    $display("resized %0d %0d %0d", d[0].size(), d[1].size(), d[2].size());
    $display("values %0d %0d", d[0][0], d[1][1]);
    e = new[2](d);
    d[1].push_back(7);
    $display("copied %0d %0d", d[1].size(), e[1].size());
  end
endmodule
