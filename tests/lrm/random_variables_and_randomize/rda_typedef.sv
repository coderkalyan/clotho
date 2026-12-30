// 18.4: an array or queue declared rand through a typedef name is randomized
// like one declared directly.
module top;
  typedef int t_arr[];
  typedef int t_queue[$];

  class C;
    rand t_arr a;
    rand t_queue q;
  endclass

  C p = new;
  int ok, drawn_a, drawn_q;

  initial begin
    p.a = new[5];
    repeat (4) p.q.push_back(0);
    ok = p.randomize();
    foreach (p.a[i]) if (p.a[i] != 0) drawn_a++;
    foreach (p.q[i]) if (p.q[i] != 0) drawn_q++;
    $display("ok=%0d", ok);
    $display("array: size=%0d drawn=%0d", p.a.size(), drawn_a);
    $display("queue: size=%0d drawn=%0d", p.q.size(), drawn_q);
  end
endmodule
