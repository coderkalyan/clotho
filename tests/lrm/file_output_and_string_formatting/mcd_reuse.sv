// $fclose of a combined descriptor closes all its files, and $fopen reuses closed
// channels: a channel left open in each round would use them all up. What is written
// through a reused channel goes to the new file, and a channel that stays open is not
// disturbed.
module mcd_reuse;
  integer keep, a, b, failed;

  task show(string label, string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("%s [", label);
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    failed = 0;
    keep = $fopen("file_output_and_string_formatting_mcd_reuse_keep.txt");
    $fwrite(keep, "first,");
    for (int i = 0; i < 40; i++) begin
      a = $fopen("file_output_and_string_formatting_mcd_reuse_a.txt");
      b = $fopen("file_output_and_string_formatting_mcd_reuse_b.txt");
      if (a == 0 || b == 0) failed = failed + 1;
      else if (i == 39) begin
        $fwrite(a, "to a");
        $fwrite(b, "to b");
      end
      if ((a | b) != 0) $fclose(a | b);
    end
    $fwrite(keep, "last");
    $fclose(keep);
    $display("failed rounds: %0d", failed);
    show("keep", "file_output_and_string_formatting_mcd_reuse_keep.txt");
    show("a", "file_output_and_string_formatting_mcd_reuse_a.txt");
    show("b", "file_output_and_string_formatting_mcd_reuse_b.txt");
  end
endmodule
