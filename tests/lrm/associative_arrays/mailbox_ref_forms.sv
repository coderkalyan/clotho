// 7.8.7, 15.4.6, 15.4.8: try_peek() and try_get() take a reference, so the element named by
// the argument is allocated once, with its initial value, even if the mailbox is empty. An
// element that exists keeps its value then.
module top;
  mailbox #(int) mi = new;
  mailbox #(string) ms = new;
  int i[int], n[int][int], p[int];
  string s[int];
  int status, calls;
  function automatic int key(int k);
    calls++;
    return k;
  endfunction
  initial begin
    status = mi.try_peek(i[2]);
    $display("empty peek %0d num %0d value %0d", status, i.num(), i[2]);
    status = mi.try_get(n[1][2]);
    $display("nested %0d num %0d %0d", status, n.num(), n[1].num());
    status = ms.try_get(s[1]);
    $display("string %0d num %0d value [%s]", status, s.num(), s[1]);
    i[2] = 5;
    status = mi.try_get(i[2]);
    $display("kept %0d value %0d", status, i[2]);
    status = mi.try_get(i[key(3)]);
    $display("index %0d calls %0d num %0d", status, calls, i.num());
    mi.put(7);
    status = mi.try_peek(p[6]);
    $display("peek %0d num %0d value %0d left %0d", status > 0, p.num(), p[6], mi.num());
  end
endmodule
