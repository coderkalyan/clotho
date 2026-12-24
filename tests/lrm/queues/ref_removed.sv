// 7.10.3, 13.5.2: a reference to an element that a method removed is outdated. The
// element lives on for the subroutine, and writes to it do not reach the queue.
module top;
  int q[$];

  function automatic void change(string tag, ref int r);
    case (tag)
      "delete one": q.delete(1);
      "pop_front": void'(q.pop_front());
      "pop_back": begin
        void'(q.pop_back());
        q.push_back(7);
      end
      "delete all": begin
        q.delete();
        q.push_back(7);
      end
    endcase
    $write("%s: holds %0d", tag, r);
    r = 99;
    $write(" then %0d, queue %0d:", r, q.size());
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  endfunction

  initial begin
    q = {10, 20, 30};
    change("delete one", q[1]);
    q = {10, 20, 30};
    change("pop_front", q[0]);
    q = {10, 20, 30};
    change("pop_back", q[2]);
    q = {10, 20, 30};
    change("delete all", q[0]);
  end
endmodule
