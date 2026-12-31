// When a whole row is the argument, each of its elements is random (18.4) and
// the elements of the other row are state variables.
module row_argument;
  int m[2][3] = '{'{1, 2, 3}, '{900, 901, 902}};
  int ok;

  initial begin
    ok = std::randomize(m[1]) with {
      foreach (m[i, j]) m[i][j] == 10 * i + j + 1;
    };
    $display("ok=%0d m=%0d %0d %0d / %0d %0d %0d", ok,
             m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2]);
  end
endmodule
