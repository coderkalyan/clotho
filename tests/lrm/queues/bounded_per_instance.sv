// 7.10, 7.10.5: a bound given by a parameter is the one of each instance. Elements
// beyond it are discarded, with a warning.
module holder #(parameter int N = 1);
  int q[$:N];

  initial begin
    for (int i = 0; i < 5; i++) q.push_back(i);
    #N $display("bound %0d size %0d last %0d", N, q.size(), q[$]);
  end
endmodule

module top;
  holder #(.N(1)) one ();
  holder #(.N(2)) two ();
endmodule
