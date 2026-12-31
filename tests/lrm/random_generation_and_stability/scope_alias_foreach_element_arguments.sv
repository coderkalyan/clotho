// An argument element is random when a loop variable selects it (18.12.1).
module foreach_element_arguments;
  int a[2] = '{900, 901};
  int ok;

  initial begin
    ok = std::randomize(a[0], a[1]) with {
      foreach (a[i]) a[i] == 10 * i + 3;
    };
    $display("ok=%0d a=%0d %0d", ok, a[0], a[1]);
  end
endmodule
