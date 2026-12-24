// 11.2.2, 11.4.5, by a ruling: queues of different sizes and associative arrays with
// different keys are not equal, even if x bits leave the elements ambiguous.
module t;
  logic [3:0] q2[$], q3[$];
  logic [3:0] m3[int], m4[int];
  initial begin
    q2.push_back(4'bxxxx);
    q2.push_back(4'd2);
    q3.push_back(4'bxxxx);
    q3.push_back(4'd2);
    q3.push_back(4'd3);
    $display("queues of 2 and 3 elements: == %b != %b", q2 == q3, q2 != q3);
    m3[3] = 4'bxxxx;
    m4[4] = 4'bxxxx;
    $display("associative arrays with keys 3 and 4: == %b != %b", m3 == m4, m3 != m4);
  end
endmodule
