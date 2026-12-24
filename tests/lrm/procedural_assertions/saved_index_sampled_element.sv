// 16.14.6.1, 16.5.1: the saved index selects an element of the sampled array, not of the current one.
// 16.6: a sampled queue element outlives its removal.
module t;
  bit clk;
  bit [1:0] v = 2'b01;
  int u[2] = '{10, 11};
  int q[$] = '{20, 21};
  int k;
  bit [1:0] hit_v, hit_u, hit_q, hit_k;
  always @(posedge clk) begin
    v = 2'b10;
    u = '{0, 0};
    q.delete();
    for (int i = 0; i < 2; i++) begin
      assert property (v[i] == (i == 0)) hit_v[i] = 1; else ;
      assert property (u[i] == 10 + i) hit_u[i] = 1; else ;
      assert property (q[i] == 20 + i) hit_q[i] = 1; else ;
    end
    for (k = 0; k < 2; k++)
      assert property (u[const'(k)] == 10 + const'(k) && k == 0) hit_k[const'(k)] = 1; else ;
  end
  initial begin
    #10 clk = 1;
    #10 $display("packed %b", hit_v);
    $display("unpacked %b", hit_u);
    $display("queue %b", hit_q);
    $display("const cast %b", hit_k);
    $finish;
  end
endmodule
