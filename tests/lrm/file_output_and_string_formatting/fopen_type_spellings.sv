// Every spelling in Table 21-6 is accepted and acts as its group does. Each round
// starts from a file that holds "abc".
module fopen_type_spellings;
  string reading [2] = '{"r", "rb"};
  string writing [5] = '{"w", "wb", "w+", "w+b", "wb+"};
  string appending [5] = '{"a", "ab", "a+", "a+b", "ab+"};
  string updating [3] = '{"r+", "r+b", "rb+"};
  string name = "file_output_and_string_formatting_fopen_type_spellings.txt";
  integer f, ch, code;

  task seed;
    integer s;
    s = $fopen(name, "w");
    $fwrite(s, "abc");
    $fclose(s);
  endtask

  task show(string label);
    integer r, c;
    r = $fopen(name, "r");
    $write("%s [", label);
    c = $fgetc(r);
    while (c != -1) begin
      $write("%c", c[7:0]);
      c = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    for (int i = 0; i < 2; i++) begin
      seed();
      f = $fopen(name, reading[i]);
      ch = $fgetc(f);
      $fclose(f);
      $display("%s reads %c", reading[i], ch[7:0]);
    end
    for (int i = 0; i < 5; i++) begin
      seed();
      f = $fopen(name, writing[i]);
      $fwrite(f, "X");
      $fclose(f);
      show(writing[i]);
    end
    for (int i = 0; i < 5; i++) begin
      seed();
      f = $fopen(name, appending[i]);
      $fwrite(f, "X");
      $fclose(f);
      show(appending[i]);
    end
    for (int i = 0; i < 3; i++) begin
      seed();
      f = $fopen(name, updating[i]);
      code = $rewind(f);
      $fwrite(f, "X");
      $fclose(f);
      show(updating[i]);
    end
  end
endmodule
