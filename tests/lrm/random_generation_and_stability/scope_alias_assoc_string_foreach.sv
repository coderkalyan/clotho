// A string loop variable selects two arguments and one state variable. It also
// selects elements of another array, which are all state variables.
module assoc_string_foreach;
  int got[string];
  int want[string];
  int ok;

  initial begin
    want["x"] = 1;
    want["y"] = 2;
    want["zz"] = 3;
    got["x"] = 900;
    got["y"] = 2;
    got["zz"] = 901;
    ok = std::randomize(got["x"], got["zz"]) with {
      foreach (got[s]) got[s] == want[s];
    };
    $display("ok=%0d num=%0d got=%0d %0d %0d", ok, got.num(),
             got["x"], got["y"], got["zz"]);
  end
endmodule
