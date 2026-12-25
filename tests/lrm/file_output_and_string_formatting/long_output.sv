// Neither a formatted string nor a line written to a file has a length limit.
module long_output;
  integer f, ch;
  int n, count;
  string s, t;

  initial begin
    n = 5000;
    s = {n{"x"}};
    $sformat(t, "<%s>", s);
    $display("$sformat: %0d", t.len());
    t = $sformatf("<%s>", s);
    $display("$sformatf: %0d", t.len());
    $swrite(t, "<%s>", s);
    $display("$swrite: %0d", t.len());
    f = $fopen("file_output_and_string_formatting_long_output.txt", "w");
    $fwrite(f, "<%s>", s);
    $fclose(f);
    f = $fopen("file_output_and_string_formatting_long_output.txt", "r");
    count = 0;
    ch = $fgetc(f);
    while (ch != -1) begin
      count++;
      ch = $fgetc(f);
    end
    $fclose(f);
    $display("$fwrite: %0d", count);
  end
endmodule
