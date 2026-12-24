// 7.10.2: queues of strings of different lengths, through every method.
module top;
  string q[$];
  string s;

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int i = 0; i < q.size(); i++) $write(" [%s]", q[i]);
    $write("\n");
  endfunction

  initial begin
    q.push_back("a much longer string than the others");
    q.push_back("");
    q.push_front("x");
    q.insert(1, "yz");
    show("filled");
    q.delete(2);
    show("deleted");
    s = q.pop_front();
    $display("front [%s]", s);
    s = q.pop_back();
    $display("back [%s]", s);
    q[0] = {q[0], "!"};
    show("changed");
  end
endmodule
