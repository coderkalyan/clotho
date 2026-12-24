// 18.14.1, Annex P: an always procedure is one static process, so its RNG
// continues from one activation to the next.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p, q;
  seq_t   in_one_go, per_activation;
  bit     clk;
  int     n;

  always @(posedge clk) begin
    if (n == 0) begin
      q = process::self();
      q.srandom(5);
    end
    per_activation[n] = $urandom;
    n++;
  end

  initial begin
    p = process::self();
    p.srandom(5);
    for (int i = 0; i < 4; i++) in_one_go[i] = $urandom;
    repeat (4) begin
      #1 clk = 1;
      #1 clk = 0;
    end
    $display("activations=%0d", n);
    $display("sequence continues: %b", per_activation == in_one_go);
  end
endmodule
