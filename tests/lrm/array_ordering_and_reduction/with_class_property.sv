// 7.12: the with expression sees the properties of the calling object and the arguments.
module top;
  class Ranker;
    int weight[3];
    int order[$];
    function void run(string label, int dir);
      order = '{0, 1, 2};
      order.sort() with (weight[item] * dir);
      $display("%s: %0d %0d %0d", label, order[0], order[1], order[2]);
    endfunction
  endclass
  Ranker p, q;
  initial begin
    p = new;
    q = new;
    p.weight = '{30, 10, 20};
    q.weight = '{1, 3, 2};
    p.run("p up", 1);
    q.run("q up", 1);
    p.run("p down", -1);
    q.run("q down", -1);
  end
endmodule
