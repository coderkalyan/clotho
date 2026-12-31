// A string key built at run time selects the argument when its characters are
// equal to the argument's key. A longer key with the same start does not.
module assoc_string_key;
  int age[string];
  string key;
  int ok;

  task automatic try_suffix(string suffix);
    key = {"a", suffix};
    age["ab"] = 25;
    age["abc"] = 30;
    ok = std::randomize(age["ab"]) with {
      age["ab"] inside {[0:50]};
      age["ab"] + age[key] == 40;
    };
    $display("key=%s ok=%0d num=%0d ab=%0d abc=%0d", key, ok, age.num(),
             age["ab"], age["abc"]);
  endtask

  initial begin
    try_suffix("b");
    try_suffix("bc");
  end
endmodule
