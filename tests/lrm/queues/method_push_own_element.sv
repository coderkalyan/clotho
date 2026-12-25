// 7.10.2.7, 13.5.1: the item is passed by value, so an element of the queue itself
// can be pushed even when the push makes the queue move its storage.
module top;
  string q[$] = {"a string too long to be stored in place"};
  int wrong;

  initial begin
    for (int i = 0; i < 40; i++) q.push_back(q[0]);
    for (int i = 0; i < q.size(); i++)
      if (q[i] != "a string too long to be stored in place") wrong++;
    $display("size %0d wrong %0d", q.size(), wrong);
  end
endmodule
