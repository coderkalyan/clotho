// m[i][j] is an argument only when both indices match. m[0][0] shares one index
// with each argument and is still a state variable.
module two_dimensional;
  int m[2][3];
  int ok;

  task automatic try_state(int state_value);
    m = '{'{state_value, 1, 900}, '{901, 11, 12}};
    ok = std::randomize(m[0][2], m[1][0]) with {
      foreach (m[i, j]) m[i][j] == 10 * i + j;
    };
    $display("ok=%0d m=%0d %0d %0d / %0d %0d %0d", ok,
             m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2]);
  endtask

  initial begin
    try_state(0);
    try_state(77);
  end
endmodule
