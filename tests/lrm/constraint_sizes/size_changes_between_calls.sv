// The program changes the sizes between the calls. Each call keeps the current
// sizes, and the loops cover all the elements that exist at that time.
module top;
  class C;
    rand bit [7:0] d[];
    rand bit [7:0] q[$];
    constraint in_d { foreach (d[i]) d[i] == i + 1; }
    constraint in_q { foreach (q[i]) q[i] == i + 5; }
  endclass

  C c;
  int ok;

  task call;
    ok = c.randomize();
    $write("ok=%0d d:", ok);
    for (int i = 0; i < c.d.size(); i++) $write(" %0d", c.d[i]);
    $write(" q:");
    for (int i = 0; i < c.q.size(); i++) $write(" %0d", c.q[i]);
    $write("\n");
  endtask

  initial begin
    c = new;
    c.d = new[2];
    c.q = {9, 9, 9};
    call;
    c.d = new[4];
    void'(c.q.pop_front());
    call;
    c.d.delete();
    c.q.push_back(9);
    c.q.push_back(9);
    call;
    c.d = new[1];
    c.q = {};
    call;
    c.d = new[3];
    c.q.push_back(9);
    call;
  end
endmodule
