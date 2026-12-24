// 11.2.2, 7.4.6: dynamic arrays, queues and associative arrays are compared by
// their contents.
module t;
  int d1[], d2[];
  int q1[$], q2[$];
  int m1[int], m2[int];
  initial begin
    d1 = new[3];
    d2 = new[3];
    for (int i = 0; i < 3; i++) begin
      d1[i] = i;
      d2[i] = i;
    end
    $display("dynamic arrays equal: == %b != %b", d1 == d2, d1 != d2);
    d2[2] = 9;
    $display("dynamic arrays differ: == %b != %b", d1 == d2, d1 != d2);
    q1.push_back(5);
    q1.push_back(6);
    q2.push_back(5);
    q2.push_back(6);
    $display("queues equal: == %b != %b", q1 == q2, q1 != q2);
    q2[1] = 9;
    $display("queues differ: == %b != %b", q1 == q2, q1 != q2);
    m1[3] = 7;
    m2[3] = 7;
    $display("associative arrays equal: == %b != %b", m1 == m2, m1 != m2);
    m2[3] = 8;
    $display("associative arrays differ: == %b != %b", m1 == m2, m1 != m2);
  end
endmodule
