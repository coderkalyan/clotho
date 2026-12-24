// 7.5.1: the target of new[] shall be a dynamic array, not a queue.
module test;
  int q[$];
  int d[];
  initial begin
    q.push_back(4);
    q.push_back(5);
    q = new[3](d);
    $display("%0d", d.size());
  end
endmodule
