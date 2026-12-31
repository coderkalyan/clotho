// An equal index into another array selects a different variable, which is a
// state variable.
module other_array_same_index;
  int a[2] = '{900, 901};
  int b[2] = '{10, 20};
  int k = 1;
  int ok;

  initial begin
    ok = std::randomize(a[1]) with { a[1] == b[k] + 1; };
    $display("ok=%0d a=%0d %0d b=%0d %0d", ok, a[0], a[1], b[0], b[1]);
  end
endmodule
